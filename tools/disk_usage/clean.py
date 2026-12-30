"""List or remove regenerable output without touching evidence or active builds."""
from dataclasses import dataclass
from concurrent.futures import ThreadPoolExecutor
from contextlib import ExitStack, contextmanager
try:
    import fcntl
except ImportError:
    import sys as _sys
    from pathlib import Path as _Path
    _sys.path.insert(0, str(_Path(__file__).resolve().parents[1]))
    from tools import queue_lock as fcntl
import importlib.util
import json
from functools import cache
from pathlib import Path
import os
import re
import shutil
import stat
import subprocess
import sys
from threading import Lock, Semaphore
import time

from decomp.tools.build_scratch import OBJECT_CACHE
from decomp.tools.workspace_readers import READERS

ROOT = Path(__file__).resolve().parents[2]
DAY = 86400.0
DENIED_TREES = ('.tools/raw-clone', '.tools/corpus', '.tools/rust-native', 'lab', 'state', 'firmware',
                'research', 'decomp', 'catalog', 'repos')
DENIED_PREFIXES = ('.tools/firmware', '.tools/ghidra_')
ALLOWED_UNDER_DENIED = ('research/corpus-project-snapshots/',)
EXPORT_SNAPSHOT_IDLE = 3600.0
DEFAULT_CATEGORIES = ('logs', 'corpus-snapshots', 'runtime-bundles', 'mod-output',
                      'rust-incremental', 'rust-target', 'rust-dedupe', 'dead-ninja', 'ninja-cache',
                      'test-builds')
# Shared by builds that run now; one cleaner at a time takes from them.
NINJA_CATEGORIES = ('dead-ninja', 'ninja-cache', 'test-builds')
INCREMENTAL_STALE = 3 * DAY
RUNTIME_BUNDLE_STALE = 3 * DAY
REQUEST_STALE = 7 * DAY
# A published generation stays readable for a day after it is superseded so a
# reader that already resolved its path can finish.
GENERATION_GRACE = DAY
# A process keeps the workspaces it built in until it exits. This also keeps a
# path it wrote down for another process, such as an image's list of inputs.
HANDOVER_GRACE = 7200.0
INCREMENTAL_ROOTS = ('fujimod/target', 'fujimod/target/emulator/rust')
GIB = 1024 ** 3
ALL_CATEGORIES = (*DEFAULT_CATEGORIES, 'rust-debug')
NATIVE_NINJA_CAP = 12 * GIB
NATIVE_NINJA_PRESSURE_CAP = 8 * GIB
# SD boot packages (tools/sd_v2_ninja.py), about 40 MB each. Every commit makes
# new ones, so in the shared limit they would push out compiled code.
SD_PACKAGES = 'sd-v2-package'
SD_PACKAGE_CAP = 2 * GIB
SD_PACKAGE_PRESSURE_CAP = GIB
SD_PACKAGE_KEY = re.compile(r'[0-9a-f]{24}')
OBJECT_CACHE_CAP = GIB
OUT_NINJA_CAP = 8 * GIB
OUT_NINJA_PRESSURE_CAP = 6 * GIB
RUNTIME_OUTPUT_CAP = 8 * GIB
RUNTIME_OUTPUT_PRESSURE_CAP = 6 * GIB
DISK_PRESSURE_FREE = 30 * GIB
# Checkout-keyed cache names: mod_ninja.identity (24 hex) and tools.ctest.ninja._id (64 hex).
CHECKOUT_KEY = re.compile(r'[0-9a-f]{24}|[0-9a-f]{64}')
OBJECT_CACHE_SHARD = re.compile(r'[0-9a-f]{2}')
OBJECT_CACHE_ENTRY = re.compile(r'[0-9a-f]{64}(?:\.o|\.[0-9a-f]{16}\.json)')
# Published generation names: ARM uses six alphanumerics, XPP a 32-hex digest,
# and the host test backend a 64-hex content key.
GENERATION_KEY = re.compile(r'[0-9a-zA-Z]{6}|[0-9a-f]{32}|[0-9a-f]{64}')
MOD_OUTPUT = re.compile(r'out(?:-[0-9a-f]{6,64})?')
_DU_SLOTS = Semaphore(12)
@dataclass(frozen=True)
class Candidate:
    category: str
    path: Path
    bytes: int
    related: tuple[Path, ...] = ()
    limit_bytes: int | None = None
    checkout: Path | None = None
    sized: bool = True
    generation: bool = False
    workspace_cache: bool = False
    object_cache: bool = False
    package: bool = False
    dedupe: object = None


def _native_build_root(root):
    """Use the shared native cache only for this checkout; isolate fixture roots."""
    root = Path(root).resolve()
    if root == ROOT.resolve():
        from decomp.tools.build import build_root

        return build_root()
    return root / '.tools/x70-build-native'


def checkout_keys(checkout):
    """The shared-cache keys that identify one checkout's Ninja workspaces."""
    from decomp.tools.mod_ninja import identity
    from tools.ctest.ninja import _id

    checkout = Path(checkout).resolve()
    return {identity(str(checkout)), _id(checkout)}


def stale_incremental(root, now):
    """List old per-crate incremental directories under managed Cargo targets."""
    for target in INCREMENTAL_ROOTS:
        base = Path(root) / target
        for incremental in sorted([*base.glob('*/incremental'), *base.glob('*/*/incremental')]):
            try:
                stale = [path for path in sorted(incremental.iterdir())
                         if _older(path, INCREMENTAL_STALE, now)]
            except OSError:
                continue
            if stale:
                yield incremental, stale


def ghidra_locked(path):
    """Whether Ghidra has a project open; it writes <name>.lock beside the .gpr."""
    try:
        names = os.listdir(path)
    except OSError:
        return True
    return any(name.endswith(('.lock', '.lock~')) for name in names)


def corpus_snapshots(root=ROOT, now=None):
    """Old analysis projects, one kept per firmware and unit, and idle export copies.

    research/corpus-project-snapshots holds a resident Ghidra analysis project
    per firmware and unit, named <firmware>-<unit>-<stamp>, beside arm-export-*
    copies of the shared X70 project that an export makes and removes. Keep the
    newest project for each firmware and unit, anything Ghidra holds open, and
    any copy an export may still be writing.
    """
    now = time.time() if now is None else now
    base = Path(root) / 'research/corpus-project-snapshots'
    if not base.is_dir() or base.is_symlink():
        return []
    found = []
    projects = {}
    for path in sorted(base.iterdir()):
        if path.is_symlink() or not path.is_dir():
            continue
        if path.name.startswith('arm-export-'):
            if not ghidra_locked(path) and _older(path, EXPORT_SNAPSHOT_IDLE, now):
                found.append(path)
            continue
        parts = path.name.rsplit('-', 2)
        if len(parts) == 3:
            projects.setdefault((parts[0], parts[1]), []).append(path)
    for paths in projects.values():
        paths.sort(key=lambda path: (path.stat().st_mtime, path.name), reverse=True)
        for path in paths[1:]:
            if not ghidra_locked(path):
                found.append(path)
    return sorted(found)


def dead_ninja_caches(ninja_root, checkouts):
    """Checkout-keyed Ninja caches whose checkout is not among ``checkouts``."""
    from decomp.tools.mod_ninja import identity
    from tools.ctest.ninja import _id

    live = set()
    for checkout in checkouts:
        checkout = Path(checkout).resolve()
        live |= {identity(str(checkout)), _id(checkout)}
    if not ninja_root.is_dir():
        return []
    return [path for path in sorted(ninja_root.iterdir())
            if path.is_dir() and CHECKOUT_KEY.fullmatch(path.name) and path.name not in live]


def _try_lock(path, *, create=False):
    """Return an exclusive nonblocking flock, or None when a user holds it."""
    path = Path(path)
    if not create and not path.exists():
        return True
    try:
        lock = path.open('a')
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        current, held = os.stat(path), os.fstat(lock.fileno())
        if (current.st_dev, current.st_ino) != (held.st_dev, held.st_ino):
            lock.close()
            return None
        return lock
    except (BlockingIOError, FileNotFoundError, NotADirectoryError, PermissionError):
        return None


@contextmanager
def _exclusive(workspace):
    """Whether no build runs in the workspace and no process may still read its files."""
    workspace = Path(workspace)
    unlocked_since = None if (workspace / '.lock').exists() else _workspace_activity(workspace)
    with ExitStack() as locks:
        for name in ('.lock', READERS):
            lock = _try_lock(workspace / name, create=True)
            if not hasattr(lock, 'close'):
                yield False
                return
            locks.enter_context(lock)
        if unlocked_since is not None:  # A lock made here is no sign of a build.
            os.utime(workspace / '.lock', (unlocked_since, unlocked_since))
        yield True


def _in_use(workspace):
    for name in ('.lock', READERS):
        lock = _try_lock(Path(workspace) / name)
        if lock is None:
            return True
        if lock is not True:
            lock.close()
    return False


def _subdirectories(path):
    try:
        entries = sorted(Path(path).iterdir())
    except (FileNotFoundError, NotADirectoryError):
        return []  # Another cleaner removed it.
    return [entry for entry in entries
            if entry.is_dir() and not entry.is_symlink() and not entry.name.startswith('.')]


def _checkout_workspaces(group):
    """Every workspace of one checkout: <key>/<backend>/<workspace>."""
    return [workspace for backend in _subdirectories(group) for workspace in _subdirectories(backend)]


def ninja_workspaces(ninja_root, *, protected=(), keys=None, shared=False):
    """The bounded-depth Ninja workspaces below a shared or checkout cache.

    `shared` adds the groups no checkout owns: a directory a build has locked is
    one workspace, any other holds one per subdirectory. A new group is counted
    without being listed here.
    """
    ninja_root = Path(ninja_root)
    if ninja_root.is_symlink() or not ninja_root.is_dir():
        return []
    protected = {Path(path).resolve() for path in protected}
    keys = None if keys is None else set(keys)
    excluded_keys = set()
    if protected:
        from decomp.tools.mod_ninja import identity
        from tools.ctest.ninja import _id

        for checkout in protected:
            excluded_keys |= {identity(str(checkout)), _id(checkout)}
    found = []
    for group in _subdirectories(ninja_root):
        if group.name.startswith('walkthrough-') or group.name == SD_PACKAGES:
            # Boot caches keep their own retention, and packages their own limit.
            continue
        if CHECKOUT_KEY.fullmatch(group.name):
            if group.name not in excluded_keys and (keys is None or group.name in keys):
                found.extend(_checkout_workspaces(group))
        elif shared and keys is None:
            found.extend([group] if (group / '.lock').is_file() else _subdirectories(group))
    return sorted(set(found))


def _ninja_requests(workspace):
    for name in ('requests', 'checks', 'libraries', 'probes'):
        base = Path(workspace) / name
        if not base.is_dir() or base.is_symlink():
            continue
        for request in sorted(base.iterdir()):
            if request.is_dir() and not request.is_symlink():
                yield request


def _request_records(workspace):
    for request in _ninja_requests(workspace):
        result = request / 'result.json'
        if result.is_file():
            yield request, result


def _request_generation(workspace, request, result):
    try:
        generation = Path(json.loads(result.read_text())['generation'])
    except (OSError, ValueError, KeyError, TypeError):
        return None
    # A result records its generation relative to the result's own directory.
    if not generation.is_absolute():
        generation = result.parent / generation
    generation = generation.resolve()
    workspace = Path(workspace).resolve()
    request = Path(request).resolve()
    if not generation.is_dir() or not generation.is_relative_to(workspace):
        return None
    if generation.is_relative_to(request):
        return generation, None
    # ARM and XPP requests publish immutable trees beside their request record.
    if (request.parent.name == 'requests' and generation.parent.parent == workspace / 'results'
            and generation.parent.name == request.name):
        return generation, generation.parent
    return None


def _generation_container(request, current, related):
    """The directory that holds one request's immutable generations."""
    if related is not None:
        return related
    parent = current.parent
    if parent.name == 'generations' and parent.parent == request:
        return parent
    return None


def _superseded_generations(request, current, related):
    """Publication generations that the result no longer names."""
    container = _generation_container(request, current, related)
    if container is None or container.is_symlink() or not container.is_dir():
        return ()
    found = []
    for entry in sorted(container.iterdir()):
        if (entry == current or entry.is_symlink() or not entry.is_dir()
                or not GENERATION_KEY.fullmatch(entry.name)):
            continue
        try:
            found.append(_NinjaGeneration(entry, entry.stat().st_mtime))
        except OSError:
            continue
    return tuple(found)


@dataclass(frozen=True)
class _NinjaGeneration:
    path: Path
    last_used: float


@dataclass
class _NinjaRequest:
    """One unleased Ninja request with the paths it owns and its last use."""
    request: Path
    workspace: Path
    result: Path
    extra: tuple[Path, ...]
    last_used: float
    stale: bool
    checkout: Path | None
    size: int = 0
    generation: Path | None = None
    generations: tuple[_NinjaGeneration, ...] = ()

    @property
    def paths(self):
        return (self.request, *self.extra)


def recorded_since(checkouts):
    """{build directory: when its record was last written} for the shared test builds of `checkouts`.

    The process preparing them keeps them all until it writes the last one, and the tests take over next.
    """
    from tools.disk_usage.recorded_builds import recorded

    found = {}
    for checkout in checkouts:
        record = Path(checkout) / 'out/test-builds.json'
        try:
            written = record.stat().st_mtime
        except OSError:
            continue
        found.update((path.resolve(), written) for path in recorded(record))
    return found


def ninja_request_records(ninja_root, *, now, protected=(), keys=None, checkout=None, prepared=None):
    """Every unleased request in one cache root, before any sizes are measured.

    Also returns the workspaces holding a request or lock an active build may
    own, and every workspace scanned, so their caches are never treated as
    evictable, or counted, while a build runs. `prepared` is `recorded_since`.
    """
    ninja_root = Path(ninja_root)
    if ninja_root.is_symlink() or not ninja_root.is_dir():
        return [], set(), []
    records = []
    busy = set()
    workspaces = []
    for workspace in ninja_workspaces(ninja_root, protected=protected, keys=keys, shared=checkout is None):
        workspaces.append(workspace)
        if _in_use(workspace):
            busy.add(workspace)
            continue
        for request, result in _request_records(workspace):
            lease = _try_lock(request / '.lease')
            if lease is None:
                busy.add(workspace)
                continue
            if lease is not True:
                lease.close()
            published = _request_generation(workspace, request, result)
            if published is None:
                busy.add(workspace)
                continue
            current, related = published
            extra = ((related,) if related is not None
                     and not related.is_relative_to(request) else ())
            try:
                last_used = max(_request_last_used(request, result), (prepared or {}).get(current, 0))
            except OSError:
                continue
            records.append(_NinjaRequest(request, workspace, result, extra, last_used,
                                         now - last_used >= REQUEST_STALE, checkout,
                                         generation=current,
                                         generations=_superseded_generations(
                                             Path(request).resolve(), current, related)))
    return records, busy, workspaces


REQUEST_PARENTS = ('requests', 'results', 'checks', 'libraries', 'probes')


@dataclass(frozen=True)
class _NinjaWorkspaceCache:
    """One rebuildable entry beside a workspace's live request results."""
    path: Path
    workspace: Path
    bytes: int
    last_used: float
    checkout: Path | None


def _workspace_activity(workspace):
    """When a workspace last built. Every build touches its lock; removing an entry does not."""
    for path in (Path(workspace) / '.lock', Path(workspace)):
        try:
            return path.stat().st_mtime
        except OSError:
            continue
    return 0.0


def _request_last_used(request, result):
    stamp = request / '.last-used'
    return (stamp if stamp.is_file() else result).stat().st_mtime


def ninja_workspace_caches(workspaces, records, *, measure, measure_many=None,
                           owners=None):
    """Measure the cache entries each workspace holds beside its live requests."""
    by_workspace = {}
    for record in records:
        by_workspace.setdefault(record.workspace, []).append(record)
    live_requests = set()
    live_containers = set()
    for records_in_workspace in by_workspace.values():
        for record in records_in_workspace:
            live_requests.add(record.request.resolve())
            live_containers.update(path.resolve() for path in record.extra)
    entries = []
    for workspace in workspaces:
        activity = _workspace_activity(workspace)
        try:
            children = sorted(workspace.iterdir())
        except OSError:
            continue
        for child in children:
            if child.name in ('.lock', READERS, OBJECT_CACHE) or child.is_symlink():
                continue
            if child.name in REQUEST_PARENTS and child.is_dir():
                try:
                    children_here = sorted(child.iterdir())
                except OSError:
                    continue
                for entry in children_here:
                    if entry.name.startswith('.') or entry.resolve() in live_requests:
                        continue
                    if entry.resolve() in live_containers:
                        continue
                    entries.append((entry, workspace, activity))
                continue
            entries.append((child, workspace, activity))
    paths = [entry for entry, _, _ in entries]
    if measure_many is not None:
        measure_many(paths)
    else:
        for path in paths:
            measure(path)
    found = []
    for entry, workspace, activity in entries:
        size = measure(entry)
        if size <= 0:
            continue
        checkout = next((record.checkout for record in by_workspace.get(workspace, ())
                         if record.checkout is not None), None)
        if checkout is None:
            checkout = (owners or {}).get(workspace.parent.parent.name)
        try:
            last_used = max(activity, entry.stat().st_mtime)
        except OSError:
            last_used = activity
        found.append(_NinjaWorkspaceCache(entry, workspace, size, last_used, checkout))
    return found


def ninja_cache_candidates(roots, *, cap_bytes, category, now=None, measure=None,
                           measure_many=None, protected=(), owners=None, prepared=None):
    """Keep every cache of one category under a single least-recently-used budget.

    The budget spans every workspace its roots contain, including checkouts a
    slot lease holds: a lease does not keep a build alive, while the workspace's
    lock and readers and the request lease do. What they keep, and anything used
    within HANDOVER_GRACE, is neither taken nor counted, so it never pushes out
    the rest. Every stale request goes first.
    Over budget, rebuildable workspace caches (fragments, generated inputs, and
    orphan request or result entries) go next by last build. Superseded
    generations of the requests that remain then go oldest first, so a current
    result stays usable, and only then do the least recently used requests go.
    """
    now = time.time() if now is None else now
    measure = du if measure is None else measure
    measure_many = ((lambda paths: [measure(path) for path in paths])
                    if measure_many is None else measure_many)
    records = []
    busy = set()
    workspaces = []
    for ninja_root, checkout in roots:
        found, skipped, scanned = ninja_request_records(
            ninja_root, now=now, protected=protected, checkout=checkout, prepared=prepared)
        busy |= skipped
        workspaces.extend(scanned)
        for record in found:
            if record.checkout is None:
                record.checkout = (owners or {}).get(record.workspace.parent.parent.name)
            records.append(record)

    def idle(last_used):
        return now - last_used >= HANDOVER_GRACE

    # A recent request stays, but its day-old superseded generations may go.
    recent = [record for record in records if not record.stale and not idle(record.last_used)]
    kept = {record.request for record in recent}
    retirable = {record.request: [generation for generation in record.generations
                                  if now - generation.last_used >= GENERATION_GRACE]
                 for record in records}
    measure_many([path for record in records for path in
                  ([generation.path for generation in retirable[record.request]]
                   if record.request in kept else record.paths)])
    total = sum(measure(generation.path) for record in recent for generation in retirable[record.request])
    for record in records:
        if record.request not in kept:
            record.size = sum(measure(path) for path in record.paths)
            total += record.size
    records.sort(key=lambda record: (record.last_used, str(record.request)))
    caches = [cache for cache in ninja_workspace_caches(
        [workspace for workspace in workspaces
         if workspace not in busy and idle(_workspace_activity(workspace))],
        records, measure=measure, measure_many=measure_many, owners=owners) if idle(cache.last_used)]
    total += sum(cache.bytes for cache in caches)

    def candidate(record):
        return Candidate(category, record.request, record.size,
                         (record.workspace, record.result, *record.extra),
                         checkout=record.checkout)

    selected = []
    seen = set()
    for record in records:
        if not record.stale:
            continue
        selected.append(candidate(record))
        seen.add(record.request)
        total -= record.size
    if total > cap_bytes:
        for cache in sorted(caches, key=lambda row: (row.last_used, str(row.path))):
            selected.append(Candidate(category, cache.path, cache.bytes,
                                      (cache.workspace,), checkout=cache.checkout,
                                      workspace_cache=True))
            total -= cache.bytes
            if total <= cap_bytes:
                break
    if total > cap_bytes:
        retiring = [(generation.last_used, generation.path, record)
                    for record in records if record.request not in seen
                    for generation in retirable[record.request]]
        measure_many(path for _, path, _ in retiring)
        for _, path, record in sorted(retiring, key=lambda row: (row[0], str(row[1]))):
            freed = measure(path)
            if freed <= 0:
                continue
            selected.append(Candidate(category, path, freed,
                                      (record.workspace, record.request, record.result),
                                      checkout=record.checkout, generation=True))
            record.size -= freed
            total -= freed
            if total <= cap_bytes:
                break
    if total > cap_bytes:
        for record in records:
            if record.request in seen or record.request in kept:
                continue
            selected.append(candidate(record))
            seen.add(record.request)
            total -= record.size
            if total <= cap_bytes:
                break
    return selected


@contextmanager
def _exclusive_request(workspace, request):
    with _exclusive(workspace) as free:
        lease = _try_lock(Path(request) / '.lease', create=True) if free else None
        if not hasattr(lease, 'close'):
            yield False
            return
        with lease:
            yield True


def remove_ninja_request(candidate):
    """Remove one request and its generations while excluding builders/readers."""
    request = candidate.path
    if len(candidate.related) < 2:
        return False
    workspace, result = candidate.related[:2]
    with _exclusive_request(workspace, request) as free:
        if not free or not result.is_file() or not request.is_dir():
            return False
        if time.time() - _request_last_used(request, result) < HANDOVER_GRACE:
            return False  # Used since the scan.
        generation = _request_generation(workspace, request, result)
        if generation is None:
            return False
        _, related = generation
        for path in (*candidate.related[2:], *((related,) if related is not None else ())):
            if path.is_dir() and not path.is_symlink():
                rmtree(path)
        rmtree(request)
        return True


def remove_ninja_generation(candidate):
    """Remove one superseded generation while excluding builders and readers."""
    if len(candidate.related) < 3:
        return False
    workspace, request, result = candidate.related[:3]
    with _exclusive_request(workspace, request) as free:
        if not free:
            return False
        published = _request_generation(workspace, request, result)
        if published is None:
            return False
        current, related = published
        path = Path(candidate.path).resolve()
        container = _generation_container(Path(request).resolve(), current, related)
        if (path == current or container is None or path.parent != container
                or path.is_symlink() or not path.is_dir()):
            return False
        freed = du(path)
        rmtree(path)
        return freed


def _remove_cache_entry(path):
    """Remove one rebuildable entry and return its allocated bytes."""
    path = Path(path)
    try:
        freed = du(path)
    except OSError:
        freed = 0
    try:
        if path.is_dir() and not path.is_symlink():
            rmtree(path)
        else:
            path.unlink(missing_ok=True)
        return freed
    except OSError:
        return 0


def _object_cache_entries(cache, now):
    """Read allocated sizes and last use without following cache symlinks."""
    if cache.is_symlink() or not cache.is_dir():
        return
    for directory in (cache, cache / 'facts'):
        if directory.is_symlink() or not directory.is_dir():
            continue
        for shard in directory.iterdir():
            if not OBJECT_CACHE_SHARD.fullmatch(shard.name) or shard.is_symlink() or not shard.is_dir():
                continue
            with os.scandir(shard) as entries:
                for entry in entries:
                    staged = entry.name.startswith('.incoming.')
                    if not (staged or OBJECT_CACHE_ENTRY.fullmatch(entry.name)):
                        continue
                    try:
                        info = entry.stat(follow_symlinks=False)
                    except FileNotFoundError:
                        continue
                    if stat.S_ISREG(info.st_mode) and (not staged or now - info.st_mtime >= DAY):
                        yield Path(entry.path), info


def _prune_object_cache(cache, cap_bytes):
    if cache.is_symlink() or not cache.is_dir():
        return False
    lock = _try_lock(cache / '.gc-lock', create=True)
    if lock is None:
        return False
    with lock:
        entries = list(_object_cache_entries(cache, time.time()))
        total = sum(info.st_blocks * 512 for _, info in entries)
        reclaimed = 0
        for path, info in sorted(entries, key=lambda row: (row[1].st_mtime_ns, row[0])):
            if total - reclaimed <= cap_bytes:
                break
            try:
                current = path.stat(follow_symlinks=False)
                if (current.st_ino, current.st_mtime_ns) != (info.st_ino, info.st_mtime_ns):
                    continue  # A build used or replaced this file since the scan.
                path.unlink()
            except FileNotFoundError:
                continue
            reclaimed += info.st_blocks * 512
        return reclaimed


def remove_ninja_workspace_caches(candidate):
    """Remove one rebuildable workspace entry while keeping every live request result."""
    if not candidate.related:
        return False
    workspace = Path(candidate.related[0]).resolve()
    raw = Path(candidate.path)
    if raw.is_symlink():
        return False
    path = raw.resolve()
    if path == workspace or path.name in ('.lock', READERS):
        return False
    if path.parent != workspace and not (
            path.parent.parent == workspace and path.parent.name in REQUEST_PARENTS):
        return False
    with _exclusive(workspace) as free:
        if not free or time.time() - _workspace_activity(workspace) < HANDOVER_GRACE:
            return False  # In use, or built in since the scan.
        live_requests = set()
        live_containers = set()
        for request, result in _request_records(workspace):
            live_requests.add(request.resolve())
            published = _request_generation(workspace, request, result)
            if published is not None:
                _, related = published
                if related is not None:
                    live_containers.add(related.resolve())
        if path in live_requests or path in live_containers:
            return False
        if not path.exists():
            return False
        return _remove_cache_entry(path)


def sd_package_candidates(workspace, *, cap_bytes, category, measure, measure_many):
    """The least recently made SD boot packages over their own limit.

    Every use copies the image into the package's directory again, so that
    directory's time is its last use. Only the holder of the workspace's lock
    reads a package.
    """
    workspace = Path(workspace)
    if workspace.is_symlink() or not workspace.is_dir():
        return []
    packages = []
    for path in _subdirectories(workspace):
        try:
            if SD_PACKAGE_KEY.fullmatch(path.name):
                packages.append((path.stat().st_mtime, path))
        except FileNotFoundError:
            continue
    measure_many([path for _, path in packages])
    total = sum(measure(path) for _, path in packages)
    selected = []
    for _, path in sorted(packages):
        if total <= cap_bytes:
            break
        selected.append(Candidate(category, path, measure(path), (workspace,), package=True))
        total -= measure(path)
    return selected


def remove_sd_package(candidate):
    """Remove one package and its Ninja registration while no build packages anything."""
    path, workspace = candidate.path, candidate.related[0]
    if path.parent != workspace or path.is_symlink() or not SD_PACKAGE_KEY.fullmatch(path.name):
        return False
    with _exclusive(workspace) as free:
        if not free or not path.is_dir():
            return False
        (workspace / 'subninjas' / f'{SD_PACKAGES}-{path.name}.ninja').unlink(missing_ok=True)
        return _remove_cache_entry(path)


def _runtime_lock_path(output):
    output = Path(output)
    return output.with_name(f'.{output.name}.build.lock')


def _runtime_last_used_path(output):
    output = Path(output)
    return output.with_name(f'.{output.name}.last-used')


def _is_runtime_bundle(path):
    path = Path(path)
    if path.is_symlink() or not path.is_dir():
        return False
    try:
        identity = json.loads((path / '.fujimod-workspace.json').read_text())
    except (OSError, ValueError):
        return False
    return (isinstance(identity, dict) and identity.get('version') == 1
            and isinstance(identity.get('target'), str))


def _canonical_bundle(path):
    parts = Path(path).parts
    return (len(parts) >= 4 and parts[-4] == 'out' and parts[-3] == 'firmware'
            and parts[-2] not in ('release', 'debug') and parts[-1] in ('release', 'debug'))


def _contains_media_store(path):
    path = Path(path)
    if not path.is_dir() or path.is_symlink():
        return False
    result = subprocess.run(['find', str(path), '-type', 'd', '-name', 'media', '-print'],
                            capture_output=True, text=True)
    if result.returncode:
        return True
    return any(media_store(Path(line)) for line in result.stdout.splitlines())


def runtime_bundles(checkout):
    """Known FujiMod image outputs; arbitrary files under out/ are not candidates."""
    checkout = Path(checkout)
    found = []
    for relative in ('.tools/fujimod', 'out/fujimod'):
        base = checkout / relative
        if base.is_dir() and not base.is_symlink():
            parents = [base, *(path for path in base.iterdir()
                                if path.is_dir() and not path.is_symlink())]
            found.extend(path for parent in parents for path in parent.iterdir()
                         if _is_runtime_bundle(path))
    firmware = checkout / 'out/firmware'
    if firmware.is_dir() and not firmware.is_symlink():
        for target in firmware.iterdir():
            if not target.is_dir() or target.is_symlink():
                continue
            found.extend(path for path in target.iterdir() if _is_runtime_bundle(path))
    return sorted(set(found))


def runtime_candidates(checkouts, *, cap_bytes, category='runtime-bundles', now=None,
                       measure=None, measure_many=None, protected=()):
    """Stale image bundles, and the least recently used ones past ``cap_bytes``.

    The cap covers only what a run may remove. A bundle in a ``protected``
    checkout or under a running build is neither selected nor counted, so
    however much those hold, they never push out another checkout's bundles.
    """
    now = time.time() if now is None else now
    measure = du if measure is None else measure
    measure_many = ((lambda paths: [measure(path) for path in paths])
                    if measure_many is None else measure_many)
    protected = {Path(path).resolve() for path in protected}
    bundles = []
    for checkout in checkouts:
        owner = Path(checkout).resolve()
        if owner in protected:
            continue
        for path in runtime_bundles(checkout):
            lock = _try_lock(_runtime_lock_path(path))
            if lock is None:
                continue
            if lock is not True:
                lock.close()
            used = _runtime_last_used_path(path)
            try:
                stamp = used.stat().st_mtime if used.is_file() else path.stat().st_mtime
            except OSError:
                continue
            bundles.append((stamp, path, owner))
    measure_many(path for _, path, _ in bundles)
    bundles.sort(key=lambda row: (row[0], str(row[1])))
    sized = [(stamp, path, measure(path), owner) for stamp, path, owner in bundles]

    def stale(stamp, path):
        return now - stamp >= RUNTIME_BUNDLE_STALE and not _canonical_bundle(path)

    # Stale bundles go whatever the cap, so only the others count toward it.
    total = sum(size for stamp, path, size, _ in sized if not stale(stamp, path))
    selected = []
    for stamp, path, size, owner in sized:
        if stale(stamp, path):
            selected.append(Candidate(category, path, size, checkout=owner))
        elif total > cap_bytes:
            selected.append(Candidate(category, path, size, checkout=owner))
            total -= size
    return selected


def checkouts(root):
    """Every checkout Git lists for ``root``'s repository, or None outside one."""
    result = subprocess.run(['git', '--no-optional-locks', 'worktree', 'list', '--porcelain', '-z'], cwd=root,
                            capture_output=True, text=True)
    if result.returncode:
        return None
    return [Path(part[9:]) for part in result.stdout.split('\0') if part.startswith('worktree ')]


def leased_checkouts(checkouts):
    """Slots with a live lease, or released by a session that may take them back next turn.

    Their outputs stay untouched without a Git scan.
    """
    if importlib.util.find_spec('tools.workspace.slots') is None:
        return set()                            # a source release has no slots
    from tools.workspace import slots

    protected = set()
    slot_root = slots.SLOTS.resolve()
    for checkout in checkouts:
        checkout = Path(checkout).resolve()
        try:
            if not checkout.is_relative_to(slot_root):
                continue
            parts = checkout.relative_to(slot_root).parts
            if not parts or not parts[0].isdigit():
                continue
            if slots.active(slots.lease(int(parts[0]))) or slots.release_note(int(parts[0])):
                protected.add(checkout)
        except (OSError, ValueError):
            protected.add(checkout)
    return protected


def live_homes(checkouts):
    """Session homes a process works in; a running Claude session's own process is one.

    A home whose session has ended has none. Every home counts as live when
    the processes cannot be listed.
    """
    from tools.workspace import slots, worktrees

    homes = [path for path in (Path(checkout).resolve() for checkout in checkouts)
             if slots.is_home(path)]
    if not homes:
        return set()
    try:
        users = worktrees.processes_using([str(path) for path in homes])
    except OSError:
        return set(homes)
    return {path for path in homes if users.get(str(path))}


def protected_checkouts(checkouts):
    """Checkouts a session works in: leased slots and the homes of running sessions."""
    return leased_checkouts(checkouts) | live_homes(checkouts)


def tracked_mod_owners(checkout):
    """Mod and library roots with tracked files, or None when Git cannot answer."""
    result = subprocess.run(
        ['git', '--no-optional-locks', '-C', str(checkout), 'ls-files', '-z', '--', 'decomp/mods'],
        capture_output=True, text=True)
    if result.returncode:
        return None
    owners = set()
    for name in result.stdout.split('\0'):
        parts = Path(name).parts
        if len(parts) < 3 or parts[:2] != ('decomp', 'mods'):
            continue
        if len(parts) == 3:
            owners.add(Path(*parts[:2]))
        elif parts[2] == 'lib':
            owners.add(Path(*parts[:3]) if len(parts) == 4 else Path(*parts[:4]))
        else:
            owners.add(Path(*parts[:3]))
    return owners


def _mod_output_owner(relative):
    parts = Path(relative).parts
    index = len(parts) - 1
    if parts[2] == 'lib':
        return Path(*parts[:3]) if index == 3 else Path(*parts[:4])
    return Path(*parts[:2]) if index == 2 else Path(*parts[:3])


def _mod_output_relative(path, checkout):
    path = Path(os.path.abspath(path))
    try:
        relative = path.relative_to(Path(checkout).resolve())
    except ValueError:
        return None
    parts = relative.parts
    if (len(parts) < 3 or parts[:2] != ('decomp', 'mods')
            or not MOD_OUTPUT.fullmatch(parts[-1])):
        return None
    return relative


def live_lease(path, now=None):
    """Whether an output directory's lease record or lock is still live."""
    now = time.time() if now is None else now
    for name in ('.lease', '.lock'):
        lock_path = Path(path) / name
        if not lock_path.is_file():
            continue
        try:
            record = json.loads(lock_path.read_text())
        except (OSError, ValueError):
            record = None
        if isinstance(record, dict):
            try:
                if float(record.get('expires', 0)) > now:
                    return True
            except (TypeError, ValueError):
                pass
        lock = _try_lock(lock_path)
        if lock is None:
            return True
        if hasattr(lock, 'close'):
            lock.close()
    return False


def mod_outputs(checkout, now=None):
    """Ignored out trees left in removed mods or libraries."""
    now = time.time() if now is None else now
    checkout = Path(checkout)
    base = checkout / 'decomp/mods'
    if not base.is_dir() or base.is_symlink():
        return []
    candidates = []
    for directory, directories, _ in os.walk(base, followlinks=False):
        directory = Path(directory)
        keep = []
        for name in directories:
            path = directory / name
            if path.is_symlink():
                continue
            if name == 'out' or name.startswith('out-'):
                if MOD_OUTPUT.fullmatch(name):
                    candidates.append(path)
                continue
            keep.append(name)
        directories[:] = keep
    if not candidates:
        return []
    owners = tracked_mod_owners(checkout)
    if owners is None:
        return []
    return sorted(path for path in candidates
                  if _mod_output_owner(path.relative_to(checkout)) not in owners
                  and not live_lease(path, now))


def du(path):
    with _DU_SLOTS:
        result = subprocess.run(['du', '-sk', str(path)], capture_output=True, text=True)
    return int(result.stdout.split()[0]) * 1024 if result.returncode == 0 and result.stdout else 0


def du_many(paths, *, workers=4, chunk=512):
    """Allocated sizes for many paths; one `du` run covers a whole chunk.

    Starting a process per candidate costs more than the walk itself when the
    candidates are small. Wide candidate lists go to a few processes in
    round-robin order, which spreads the large trees across them.
    """
    unique = list(dict.fromkeys(Path(os.path.abspath(path)) for path in paths))
    if not unique:
        return {}
    shares = [unique[index::workers] for index in range(min(workers, len(unique)))]

    def run(share):
        sizes = {}
        for start in range(0, len(share), chunk):
            with _DU_SLOTS:
                result = subprocess.run(['du', '-sk', *map(str, share[start:start + chunk])],
                                        capture_output=True, text=True)
            # du exits non-zero when one argument vanished while others still
            # printed their size, so read every line it produced.
            for line in result.stdout.splitlines():
                parts = line.split(maxsplit=1)
                if len(parts) != 2:
                    continue
                try:
                    sizes[Path(parts[1])] = int(parts[0]) * 1024
                except ValueError:
                    continue
        return sizes

    sizes = {}
    with ThreadPoolExecutor(max_workers=len(shares)) as pool:
        for partial in pool.map(run, shares):
            sizes.update(partial)
    return sizes


def du_parallel(path, *, workers=16):
    """Size a wide output tree by its immediate children; one `du` serializes a large mod out."""
    path = Path(path)
    try:
        children = [entry.path for entry in os.scandir(path)]
    except OSError:
        return du(path)
    if len(children) < 32:
        return du(path)
    with ThreadPoolExecutor(max_workers=min(workers, len(children))) as pool:
        return sum(pool.map(du, children))


MEDIA_STORE_PARTS = ('builds', 'current', 'frontier')


def media_store(path):
    """Whether `path` is a walkthrough media store's `media` directory."""
    path = Path(path)
    return path.name == 'media' and any((path / part).is_dir() for part in MEDIA_STORE_PARTS)


def in_media_store(path, root):
    """Whether `path` is a media store, lies inside one, or directly holds one."""
    path = Path(os.path.abspath(path))
    root = Path(os.path.abspath(root))
    for directory in (path, *path.parents):
        if not directory.is_relative_to(root):
            break
        if media_store(directory) or (directory != root and media_store(directory / 'media')):
            return True
    return False


def denied(path, root=ROOT):
    root = Path(root).resolve()
    path = Path(path)
    lexical = Path(os.path.abspath(path))
    if not lexical.is_relative_to(root):
        return True
    if in_media_store(lexical, root):
        return True
    relative = lexical.relative_to(root)
    resolved = path.resolve()
    tools_root = (root / '.tools').resolve()
    if relative.parts and relative.parts[0] == '.tools':
        if not resolved.is_relative_to(tools_root):
            return True
        resolved_relative = Path('.tools') / resolved.relative_to(tools_root)
    elif resolved.is_relative_to(root):
        resolved_relative = resolved.relative_to(root)
    else:
        return True
    def protected(value):
        value = value.as_posix()
        if any(value.startswith(prefix) for prefix in ALLOWED_UNDER_DENIED):
            return False
        if any(value == tree or value.startswith(tree + '/') for tree in DENIED_TREES):
            return True
        # Prefixes name evidence trees whose name carries a variant suffix
        # (firmware-sources, firmware-x). A sibling log such as
        # .tools/firmware-facts-byte-tests.log shares the prefix but is not
        # evidence and must stay a cleanup candidate; every other prefixed path
        # stays protected.
        if value == '.tools' or value.startswith('.tools/'):
            parts = value.split('/')
            name = parts[1] if len(parts) > 1 else ''
            for prefix in DENIED_PREFIXES:
                head = prefix.rsplit('/', 1)[-1]
                if name.startswith(head):
                    entry = root / '.tools' / name
                    log = len(parts) == 2 and name.endswith('.log') and not entry.is_dir()
                    return not log
        return False
    return protected(relative) or protected(resolved_relative)


def _older(path, seconds, now):
    return now - path.stat().st_mtime >= seconds


def find(root=ROOT, categories=DEFAULT_CATEGORIES, *, now=None, measure=du, preview=False):
    now = time.time() if now is None else now
    root = Path(root).resolve()
    measure_tree = measure
    measured_sizes = {}
    measure_lock = Lock()
    profile = bool(os.environ.get('FUJIMOD_DISK_CLEAN_PROFILE'))

    def report_phase(name, started):
        if profile:
            print(f'disk-clean phase {name}: {time.perf_counter() - started:.2f}s',
                  file=sys.stderr, flush=True)

    def measure(path):
        path = Path(os.path.abspath(path))
        with measure_lock:
            if path in measured_sizes:
                return measured_sizes[path]
        size = measure_tree(path)
        with measure_lock:
            return measured_sizes.setdefault(path, size)

    def measure_many(paths, workers=8):
        """Size independent candidates together; hundreds of small `du`s dominate a serial scan."""
        unique = list(dict.fromkeys(Path(os.path.abspath(path)) for path in paths))
        with measure_lock:
            missing = [path for path in unique if path not in measured_sizes]
        if not missing:
            return
        if measure_tree is du and len(missing) > 2:
            sizes = du_many(missing, workers=workers)
        else:
            with ThreadPoolExecutor(max_workers=min(workers, len(missing))) as pool:
                sizes = dict(zip(missing, pool.map(measure_tree, missing)))
        with measure_lock:
            for path, size in sizes.items():
                measured_sizes.setdefault(path, size)

    def gather(items, scan, workers=4):
        """Scan independent checkouts together; each scan walks its own output tree."""
        items = list(items)
        if len(items) < 2:
            return [row for item in items for row in scan(item)]
        with ThreadPoolExecutor(max_workers=min(workers, len(items))) as pool:
            return [row for group in pool.map(scan, items) for row in group]

    setup_started = time.perf_counter()
    tools = root / '.tools'
    found = []
    if 'logs' in categories:
        found += [('logs', p) for p in sorted(tools.glob('*.log')) if p.is_file() and _older(p, DAY, now)]
    if 'corpus-snapshots' in categories:
        found += [('corpus-snapshots', p) for p in corpus_snapshots(root, now)]
    if 'rust-debug' in categories:
        if (root / 'fujimod/target/debug').is_dir():
            found.append(('rust-debug', root / 'fujimod/target/debug'))

    needs_checkouts = {'runtime-bundles', 'mod-output', 'test-builds', 'rust-target',
                       'dead-ninja', 'ninja-cache',
                       'rust-incremental', 'rust-dedupe'} & set(categories)
    listed = checkouts(root) if needs_checkouts else None
    checkout_roots = listed or [root]
    protected = protected_checkouts(checkout_roots) if listed is not None else set()
    eligible_checkouts = [checkout for checkout in checkout_roots
                          if Path(checkout).resolve() not in protected]
    native_root = (_native_build_root(root)
                   if {'dead-ninja', 'ninja-cache'} & set(categories) else None)
    native_ninja = native_root / 'ninja' if native_root is not None else None
    from tools.disk_usage import rust_targets

    cargo_targets = ([target for checkout in checkout_roots
                      for target in rust_targets.local_targets(checkout)]
                     if 'rust-target' in categories else [])
    candidates = []
    if not preview:
        measure_many(path for _, path in found)
    for category, path in found:
        if category != 'rust-debug' and denied(path, root):
            raise AssertionError(f'refusing to clean protected path {path}')
        candidates.append(Candidate(category, path, measure(path) if not preview else 0,
                                    checkout=root, sized=not preview))
    report_phase('base', setup_started)

    def runtime_bundle_phase():
        pressure = shutil.disk_usage(root).free < DISK_PRESSURE_FREE
        cap = RUNTIME_OUTPUT_PRESSURE_CAP if pressure else RUNTIME_OUTPUT_CAP
        return runtime_candidates(checkout_roots, cap_bytes=cap, now=now,
                                  measure=measure, measure_many=measure_many,
                                  protected=protected)

    def mod_output_phase():
        result = []
        outputs = gather(checkout_roots,
                         lambda checkout: [(checkout, path) for path in mod_outputs(checkout, now)])
        if not outputs:
            return result
        if preview:
            sizes = [0] * len(outputs)
        elif measure_tree is du:
            def size(path):
                key = Path(os.path.abspath(path))
                with measure_lock:
                    if key in measured_sizes:
                        return measured_sizes[key]
                value = du_parallel(key)
                with measure_lock:
                    return measured_sizes.setdefault(key, value)
            with ThreadPoolExecutor(max_workers=min(4, len(outputs))) as pool:
                sizes = list(pool.map(size, (path for _, path in outputs)))
        else:
            measure_many(path for _, path in outputs)
            sizes = [measure(path) for _, path in outputs]
        for (checkout, path), size in zip(outputs, sizes):
            result.append(Candidate('mod-output', path, size, checkout=checkout,
                                    sized=not preview))
        return result

    def dead_ninja_phase():
        if listed is None:
            return []
        dead = dead_ninja_caches(native_root / 'ninja', listed)
        if not preview:
            measure_many(dead)
        return [Candidate('dead-ninja', path, measure(path) if not preview else 0,
                          sized=not preview) for path in dead]

    def ninja_phase():
        pressure = shutil.disk_usage(root).free < DISK_PRESSURE_FREE
        ninja_cap = NATIVE_NINJA_PRESSURE_CAP if pressure else NATIVE_NINJA_CAP
        owners = {key: checkout for checkout in checkout_roots
                  for key in checkout_keys(checkout)}
        result = ninja_cache_candidates(
            [(native_ninja, None)], cap_bytes=ninja_cap, category='ninja-cache', now=now,
            measure=measure, measure_many=measure_many, owners=owners,
            prepared=recorded_since(checkout_roots))
        result += sd_package_candidates(
            native_ninja / SD_PACKAGES, category='ninja-cache',
            cap_bytes=SD_PACKAGE_PRESSURE_CAP if pressure else SD_PACKAGE_CAP,
            measure=measure, measure_many=measure_many)
        cache = native_root / OBJECT_CACHE
        size = sum(info.st_blocks * 512 for _, info in _object_cache_entries(cache, now))
        if size > OBJECT_CACHE_CAP:
            result.append(Candidate('ninja-cache', cache, size - OBJECT_CACHE_CAP,
                                    limit_bytes=OBJECT_CACHE_CAP, object_cache=True))
        return result

    def test_builds_phase():
        pressure = shutil.disk_usage(root).free < DISK_PRESSURE_FREE
        cap = OUT_NINJA_PRESSURE_CAP if pressure else OUT_NINJA_CAP
        return ninja_cache_candidates(
            [(checkout / 'out/ninja', checkout) for checkout in checkout_roots],
            cap_bytes=cap, category='test-builds', now=now, measure=measure,
            measure_many=measure_many)

    def rust_target_phase():
        result = []
        protected_targets = {target for target, project in cargo_targets
                             if project.parent.resolve() in protected}
        targets = [entry for entry in cargo_targets if entry[0] not in protected_targets]
        measure_many((target for target, _ in targets), workers=8)
        plans = list(rust_targets.target_plan(
            root, targets=targets, measure=measure, recency=rust_targets.newest_activity))
        available = []
        if plans:
            with ThreadPoolExecutor(max_workers=min(8, len(plans))) as pool:
                available = list(pool.map(lambda plan: rust_targets.sweep_available(plan[1]), plans))

        def target_candidate(item):
            (target, project, cap, reclaim), usable = item
            if not usable:
                print(f'Skipping [rust-target] {target}: cargo-sweep is not active in {project}',
                      flush=True)
                return None
            with rust_targets.target_locks(target, wait=False) as locks:
                if locks is None:
                    return None
                return Candidate('rust-target', target, reclaim, (project,), cap,
                                 project.parent.resolve())
        if plans:
            with ThreadPoolExecutor(max_workers=min(8, len(plans))) as pool:
                candidates = pool.map(target_candidate, zip(plans, available))
            result.extend(candidate for candidate in candidates if candidate is not None)
        return result

    def rust_incremental_phase():
        result = []
        found_incremental = []
        for checkout in eligible_checkouts:
            for incremental, stale in stale_incremental(checkout, now):
                found_incremental.append((checkout, incremental, stale))
        if not preview:
            measure_many(path for _, _, stale in found_incremental for path in stale)
        for checkout, incremental, stale in found_incremental:
            result.append(Candidate('rust-incremental', incremental,
                                    sum(measure(path) for path in stale) if not preview else 0,
                                    related=(checkout / 'fujimod/target',),
                                    checkout=checkout, sized=not preview))
        return result

    def rust_dedupe_phase():
        # Leased checkouts take part: sharing keeps every file's bytes, and a
        # target is changed only under its build locks.
        from tools.disk_usage import cargo_dedupe
        if sys.platform != 'darwin':
            return []
        return [Candidate('rust-dedupe', plan.target, 0, sized=False, dedupe=plan)
                for plan in cargo_dedupe.plan(cargo_dedupe.checkout_targets(checkout_roots))]

    phases = [(category, phase) for category, phase in (
        ('runtime-bundles', runtime_bundle_phase),
        ('mod-output', mod_output_phase),
        ('dead-ninja', dead_ninja_phase),
        ('ninja-cache', ninja_phase),
        ('test-builds', test_builds_phase),
        ('rust-target', rust_target_phase),
        ('rust-incremental', rust_incremental_phase),
        ('rust-dedupe', rust_dedupe_phase)) if category in categories]

    def run_phase(item):
        category, phase = item
        started = time.perf_counter()
        try:
            return phase()
        finally:
            report_phase(category, started)

    if len(phases) == 1:
        candidates.extend(run_phase(phases[0]))
    elif phases:
        with ThreadPoolExecutor(max_workers=min(3, len(phases))) as pool:
            for group in pool.map(run_phase, phases):
                candidates.extend(group)

    return candidates


def prune_bound_outputs(root=ROOT):
    """Apply only hard output caps; build cleanup calls this after a Ninja build."""
    categories = ('runtime-bundles', 'rust-target', 'ninja-cache', 'test-builds')
    candidates = find(root, categories)
    reclaimed = 0
    for candidate in candidates:
        removed = remove(candidate, root)
        if removed is False:
            continue
        reclaimed += candidate.bytes if removed is None or removed is True else removed
    return reclaimed


@contextmanager
def lock_ninja_snapshot(workspaces):
    """Keep graph writers out from reference discovery through snapshot pruning."""
    with ExitStack() as locks:
        for workspace in workspaces:
            for name in ('.lock', '.metadata-lock'):
                lease = _try_lock(workspace / name, create=name == '.lock')
                if lease is None:
                    raise RuntimeError(f'Cannot prune a snapshot while {workspace / name} is held')
                if lease is not True:
                    locks.enter_context(lease)
        yield


def _registered_subninjas(workspace):
    from decomp.tools.ninja_graph import workspace_manifest

    text = (workspace / 'build.ninja').read_text()
    names, prefixes = [], set()
    for line in text.splitlines():
        matched = re.fullmatch(r'subninja (.*/)?subninjas/([^/]+)', line)
        if matched is None:
            continue
        prefixes.add((matched[1] or '') + 'subninjas/')
        names.append(matched[2])
    if any(not re.fullmatch(r'[a-zA-Z0-9][a-zA-Z0-9_.-]*\.ninja', name) for name in names):
        return None
    if len(prefixes) > 1:
        return None
    prefix = next(iter(prefixes), 'subninjas/')
    builddir = next((line.removeprefix('builddir = ') for line in text.splitlines()
                     if line.startswith('builddir = ')), '.')
    if text != workspace_manifest(names, builddir=builddir, prefix=prefix):
        return None
    return {name: workspace / 'subninjas' / name for name in names}


def _subninja_outputs(fragment, cwd):
    """Identify outputs in a fragment emitted by ninja_graph.Graph, resolved from Ninja's `cwd`."""
    outputs = set()
    with fragment.open() as lines:
        for line in lines:
            if line.startswith(('include ', 'subninja ')):
                return None
            if not line.startswith('build '):
                continue
            matched = re.fullmatch(r'build ((?:\$[ $:]|[^$:\n])+): [^\n]+\n', line)
            if matched is None or ' |@ ' in line:
                return None
            for name in re.findall(r'(?:\$[ $:]|[^$: |])+', matched[1]):
                name = re.sub(r'\$(.)', r'\1', name)
                outputs.add(Path(os.path.normpath(cwd / name)))
    return outputs


def retire_ninja_registrations(workspace, requested, targets, inputs_for):
    """Retire producer fragments outside this completed job's target closure.

    Ninja determines dependencies. Keep each generated fragment as a unit
    because its rules and secondary outputs belong to the same registration.
    Unrecognized manifests and workspaces with active readers stay intact.
    """
    from decomp.tools.ninja_graph import workspace_cwd, workspace_manifest_from, write_if_changed

    if not requested or any(live_lease(request) for request in _ninja_requests(workspace)):
        return 0
    fragments = _registered_subninjas(workspace)
    if not fragments:
        return 0
    # Fragments spell outputs from where Ninja runs: the checkout, for a
    # checkout-relative build root.
    cwd = workspace_cwd(workspace)
    outputs = {name: _subninja_outputs(fragment, cwd) for name, fragment in fragments.items()}
    if None in outputs.values() or set().union(*outputs.values()) != targets:
        return 0

    pending = requested & targets
    if not pending:
        return 0
    kept = {name for name, paths in outputs.items() if not paths or name == 'missing-inputs.ninja'}
    while pending:
        reached = inputs_for(pending) | pending
        selected = {name for name in outputs.keys() - kept if not reached.isdisjoint(outputs[name])}
        kept.update(selected)
        pending = set().union(*(outputs[name] for name in selected)) - reached
    retired = fragments.keys() - kept
    if retired:
        write_if_changed(workspace / 'build.ninja', workspace_manifest_from(workspace, cwd, kept))
    return len(retired)


def _snapshot_control_paths(workspaces, references, generation_containers):
    """Ninja and its publishers also store state outside their declared nodes."""
    for workspace in workspaces:
        for name in ('build.ninja', '.ninja_log', '.ninja_deps', '.lock', '.metadata-lock'):
            yield workspace / name
        fragments = _registered_subninjas(workspace)
        if fragments is None:
            yield workspace / 'subninjas'
        else:
            yield from fragments.values()
        if workspace.parent.name == 'indexes':
            yield workspace / 'inputs.json'
            yield workspace / 'file-metadata.json'
        for request in _ninja_requests(workspace):
            result = request / 'result.json'
            # A live reader can still hold a superseded generation by path.
            # The writer locks keep the current result stable for new readers.
            if live_lease(request):
                yield request
                if request.parent.name == 'requests':
                    yield workspace / 'results' / request.name
                continue
            published = _request_generation(workspace, request, result) if result.is_file() else None
            if published is not None:
                current, related = published
                container = _generation_container(request, current, related)
                if container is not None:
                    generation_containers.add(container)
            if result not in references:
                continue
            yield request / '.lease'
            yield request / '.last-used'
            if published is not None:
                yield current
            replay = request / 'replay.ninja'
            if replay.is_file():
                yield replay
                context = replay.with_suffix('.json')
                yield context
                if context.is_file():
                    # The saved replay has its own configuration gate around
                    # build.ninja. Its input list is recorded alongside it.
                    yield from map(Path, json.loads(context.read_text())['inputs'])


def _snapshot_reachability(roots, references, generation_containers):
    """Keep referenced paths, whole directory outputs, and their symlink targets."""
    @cache
    def target_of(path):
        return Path(os.path.normpath(path.parent / path.readlink())) if path.is_symlink() else None

    pending = sorted(set(references), key=lambda path: -len(path.parts))
    seen, prefixes, trees = set(), set(), set()
    while pending:
        path = pending.pop()
        if path in seen:
            continue
        seen.add(path)
        root = next((root for root in roots if path.is_relative_to(root)), None)
        if root is None:
            resolved = path.resolve()
            if any(resolved.is_relative_to(root) for root in roots):
                pending.append(resolved)
            continue
        lineage = (path, *(parent for parent in path.parents if parent.is_relative_to(root)))
        for component in reversed(lineage):
            prefixes.add(component)
            if (target := target_of(component)) is not None:
                pending.append(target / path.relative_to(component))
                break
            if component != path and component.parent in generation_containers:
                # A graph can consume one member of an immutable publication.
                # Its remaining members still belong to that generation.
                pending.append(component)
        else:
            if path.is_dir() and trees.isdisjoint(lineage):
                trees.add(path)
                # A directory output is opaque to Ninja. Traverse its links too,
                # since they can point at scratch outside the output directory.
                for parent, directories, files in os.walk(path):
                    for name in (*directories, *files):
                        if (target := target_of(Path(parent) / name)) is not None:
                            pending.append(target)
    return prefixes, trees


def prune_ninja_snapshot(roots, workspaces, references):
    """Retire unreferenced entries from the quiescent job's two snapshot roots.

    The caller holds the workspace locks and has collected references across
    both roots. Unlike the interactive disk budget, a snapshot has no grace
    period for unleased generations. Retained file and directory times are
    left as Ninja saw them before the sweep.
    """
    generation_containers = set()
    controls = _snapshot_control_paths(workspaces, references, generation_containers)
    references = references.union(controls)
    prefixes, trees = _snapshot_reachability(roots, references, generation_containers)
    removed = 0
    for root in roots:
        for parent, directories, files in os.walk(root):
            parent = Path(parent)
            if parent in trees:
                directories.clear()
                continue
            stale = [parent / name for name in (*directories, *files) if parent / name not in prefixes]
            directories[:] = [name for name in directories if parent / name in prefixes]
            if not stale:
                continue
            original = parent.stat()
            for path in stale:
                if path.is_dir() and not path.is_symlink():
                    rmtree(path)
                else:
                    path.unlink()
            os.utime(parent, ns=(original.st_atime_ns, original.st_mtime_ns))
            removed += len(stale)
    return removed


def prune_stale_incremental(root=ROOT, only=None):
    """Delete every stale incremental cache; builds call this so the caches never pile up."""
    from tools.disk_usage import rust_targets

    target = Path(root) / 'fujimod/target'
    if not target.is_dir():
        return 0
    freed = 0
    with rust_targets.target_locks(target, wait=False) as locks:
        if locks is None:
            return 0
        for incremental, stale in stale_incremental(root, time.time()):
            if only is not None and incremental != Path(only):
                continue
            for path in stale:
                freed += du(path)
                rmtree(path)
    return freed


def rmtree(path):
    """Remove read-only generated trees without following their symlinks.

    Another process may remove part or all of the tree at the same time; what
    is already gone counts as removed.
    """
    for directory, _, _ in os.walk(path, topdown=True, followlinks=False):
        try:
            mode = stat.S_IMODE(os.lstat(directory).st_mode)
            if mode & stat.S_IWUSR == 0:
                os.chmod(directory, mode | stat.S_IRWXU)
        except FileNotFoundError:
            continue

    def already_gone(function, name, error):
        if not isinstance(error, FileNotFoundError):
            raise error

    shutil.rmtree(path, onexc=already_gone)


def remove(candidate, root=ROOT):
    if candidate.category == 'mod-output':
        checkout = candidate.checkout
        if checkout is None:
            return False
        relative = _mod_output_relative(candidate.path, checkout)
        if relative is None:
            return False
        owners = tracked_mod_owners(checkout)
        if owners is None or _mod_output_owner(relative) in owners:
            return False
        if live_lease(candidate.path):
            return False
        if candidate.path.is_dir() and not candidate.path.is_symlink():
            rmtree(candidate.path)
            return True
        return False
    if candidate.category == 'rust-incremental':
        return prune_stale_incremental(candidate.checkout or root, candidate.path)
    if candidate.category == 'corpus-snapshots':
        if candidate.path.is_symlink() or not candidate.path.is_dir():
            return False
        if ghidra_locked(candidate.path):
            return False
        rmtree(candidate.path)
        return True
    if candidate.category == 'rust-dedupe':
        from tools.disk_usage import cargo_dedupe
        freed = cargo_dedupe.apply(candidate.dedupe)
        return False if freed is None else freed
    if candidate.category == 'rust-target':
        from tools.disk_usage import rust_targets

        project = candidate.related[0]
        with rust_targets.target_locks(candidate.path, wait=False) as locks:
            if not locks or rust_targets.allocated_bytes(candidate.path) <= candidate.limit_bytes:
                return False
            before = rust_targets.allocated_bytes(candidate.path)
            try:
                rust_targets.sweep(project, candidate.path, candidate.limit_bytes, dry_run=False)
            except rust_targets.SweepUnavailable as error:
                print(f'Skipping [rust-target] {candidate.path}: {error}', flush=True)
                return False
            return max(0, before - rust_targets.allocated_bytes(candidate.path))
    elif candidate.category == 'rust-debug':
        # Through Cargo, not rm: release builds stay and Cargo's bookkeeping stays valid.
        subprocess.run(['cargo', 'clean', '--profile', 'dev', '--manifest-path', str(root / 'fujimod/Cargo.toml')],
                       check=True, cwd=root)
    elif candidate.category in ('ninja-cache', 'test-builds'):
        if candidate.object_cache:
            return _prune_object_cache(candidate.path, candidate.limit_bytes)
        if candidate.package:
            return remove_sd_package(candidate)
        if candidate.workspace_cache:
            return remove_ninja_workspace_caches(candidate)
        if candidate.generation:
            return remove_ninja_generation(candidate)
        return remove_ninja_request(candidate)
    elif candidate.category == 'dead-ninja':
        return remove_dead_ninja(candidate.path)
    elif candidate.category == 'runtime-bundles':
        output = next((parent for parent in (candidate.path, *candidate.path.parents)
                       if _is_runtime_bundle(parent) or _canonical_bundle(parent)), candidate.path)
        runtime_bundle = _is_runtime_bundle(candidate.path)
        locks = []
        try:
            for target in (output,):
                lock = _try_lock(_runtime_lock_path(target), create=True)
                if not hasattr(lock, 'close'):
                    return False
                locks.append(lock)
            if candidate.checkout is not None and denied(candidate.path, candidate.checkout):
                return False
            if _contains_media_store(candidate.path):
                return False
            rmtree(candidate.path)
            if runtime_bundle:
                _runtime_last_used_path(candidate.path).unlink(missing_ok=True)
            return candidate.bytes
        finally:
            for lock in reversed(locks):
                lock.close()
    elif candidate.path.is_dir():
        rmtree(candidate.path)
    else:
        candidate.path.unlink()


def remove_dead_ninja(path):
    """Remove an orphan cache while excluding every request writer and reader."""
    path = Path(path)
    if not path.is_dir():
        return False
    with ExitStack() as held:
        for workspace in _checkout_workspaces(path):
            if not held.enter_context(_exclusive(workspace)):
                return False
            for request, _ in _request_records(workspace):
                lease = _try_lock(request / '.lease', create=True)
                if not hasattr(lease, 'close'):
                    return False
                held.enter_context(lease)
        rmtree(path)
        return True


def shown(path, root):
    return path.relative_to(root) if path.is_relative_to(root) else path


@contextmanager
def _only_cleaner(root):
    """Whether this is the only cleaner of the build caches.

    The collector builds start holds the same lock while it runs, so a process
    that keeps the lock pauses every cleaner on the machine.
    """
    native_root = _native_build_root(root)
    if not native_root.is_dir():
        yield True
        return
    lock = _try_lock(native_root / '.gc-lock', create=True)
    if lock is None:
        yield False
        return
    with lock:
        yield True


def run(*, apply=False, categories=DEFAULT_CATEGORIES, root=ROOT):
    if not apply or not set(categories) & set(NINJA_CATEGORIES):
        return _run(apply=apply, categories=categories, root=root)
    with _only_cleaner(root) as alone:
        if not alone:
            skipped = [category for category in categories if category in NINJA_CATEGORIES]
            categories = [category for category in categories if category not in NINJA_CATEGORIES]
            print(f"Skipping [{', '.join(skipped)}]: another cleaner is running, or cleaning is paused "
                  f"({_native_build_root(root) / '.gc-lock'} is held)", flush=True)
        return _run(apply=apply, categories=categories, root=root)


def _run(*, apply, categories, root):
    candidates = find(root, categories, preview=not apply)
    grouped = {}
    for candidate in candidates:
        row = grouped.setdefault(candidate.category,
                                 dict(items=0, bytes=0, kept=0, paths=[],
                                      sized_items=0, unsized_items=0))
        if apply:
            removed = remove(candidate, root)
            if removed is False:
                row['kept'] += 1
                continue
            row['items'] += 1
            row['bytes'] += candidate.bytes if removed is None or removed is True else removed
        else:
            row['items'] += 1
            row['bytes'] += candidate.bytes
        row['sized_items' if candidate.sized else 'unsized_items'] += 1
        if len(row['paths']) < 3:
            row['paths'].append(shown(candidate.path, root))
    total = sum(row['bytes'] for row in grouped.values())
    for category, row in sorted(grouped.items()):
        action = 'Removed' if apply else 'Would remove'
        suffix = f", kept {row['kept']} active or changed" if row['kept'] else ''
        if row['sized_items'] and row['unsized_items']:
            amount = (f", {row['bytes'] / 1e9:.2f} GB for {row['sized_items']} items, "
                      f"{row['unsized_items']} measured on apply")
        elif row['sized_items']:
            amount = f", {row['bytes'] / 1e9:.2f} GB"
        else:
            amount = ', size measured on apply'
        print(f"{action} [{category}]: {row['items']} items{amount}{suffix}",
              flush=True)
        for path in row['paths']:
            print(f'  {path}', flush=True)
        omitted = row['items'] + row['kept'] - len(row['paths'])
        if omitted > 0:
            print(f'  and {omitted} more', flush=True)
    sized_items = sum(row['sized_items'] for row in grouped.values())
    unsized_items = sum(row['unsized_items'] for row in grouped.values())
    summary = (f'{"Freed" if apply else "Reclaimable"}: {total / 1e9:.2f} GB in '
               f'{sized_items} items')
    if unsized_items:
        summary += (f'; {unsized_items} more item'
                    + ('s' if unsized_items != 1 else '') + ' measured on apply')
    print(summary + ' (rust-debug is opt-in)', flush=True)
    return candidates
